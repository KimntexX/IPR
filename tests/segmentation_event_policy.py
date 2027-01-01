"""Confirmed event overlay; preserve historical assignments and protect reserved events."""
def quarantine_reserved_event(rows, camera, first_day, last_day, event_id):
    members=[row for row in rows if row.get('camera')==camera
             and first_day<=row['leakage_group'].split('|')[-1]<=last_day]
    if not members or not any(row['split']=='test' for row in members):
        raise ValueError('Expected confirmed event with a reserved test member')
    ids={row['id'] for row in members}
    result=[]
    for row in rows:
        new=dict(row)
        if row['id'] in ids:
            new['confirmed_event_id']=event_id
            new['role']='locked_test' if row['split']=='test' else 'quarantined_reserved_event'
        result.append(new)
    return result
